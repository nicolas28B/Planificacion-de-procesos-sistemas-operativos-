/**
 * @file
 * @brief Planificación de procesos
 * @author Erwin Meza Vega <emezav@unicauca.edu.co>
 *
 */

#include <math.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sched.h"

/**
 * @brief Adiciona el tiempo de espera a los procesos listos
 * @param processes Lista de procesos
 * @param current_process Proceso que tuvo la CPU
 * @param current_time Tiempo actual
 * @param current_slice Cantidad de tiempo que el proceso tuvo la CPU
 */
void add_waiting_time(list *processes, process *current_process, int current_time, int current_slice);

/**
 * @brief Crea una nueva slice de tiempo
 * @param type Tipo de slice de tiempo (CPU, WAIT)
 * @param from Tiempo de inicio
 * @param to Tiempo de finalizacion
 * @return Nueva slice.
 */
slice *create_slice(slice_type type, int from, int to);

/**
 * @brief Imprime las asignaciones de CPU y tiempo de espera de un proceso.
 * @param p Proceso a imprimir
 */
void print_slices(process *p);

/* Rutina para la planificacion.*/
void schedule(list *processes, priority_queue *queues, int nqueues)
{
  int i, j;
  list *sequence; /* secuencia de ejecucion */
  sequence_item *si;
  node_iterator it;
  slice *sl;

  int total_procs = (processes) ? processes->count : 0;
  if (total_procs == 0) {
    printf("No hay procesos para simular\n");
    return;
  }

  /* Inicializar colas con procesos */
  prepare(processes, queues, nqueues);

  /* tiempo inicial: menor arrival_time */
  int current_time = INT_MAX;
  for (it = head(processes); it != 0; it = next(it)) {
    process *p = (process *)it->data;
    if (p->arrival_time < current_time) current_time = p->arrival_time;
  }
  if (current_time == INT_MAX) current_time = 0;

  sequence = create_list();
  int completed = 0;

  /* auxiliares para compactar secuencia */
  int last_pid = -1;
  int last_dur = 0;

  while (completed < total_procs) {
        for (i = 0; i < nqueues; ++i) {
      while (!empty(queues[i].arrival)) {
        process *p = (process *)front(queues[i].arrival);
        if (p->arrival_time <= current_time) {
          pop_front(queues[i].arrival);

          if (queues[i].strategy == SJF) {
            insert_ordered(queues[i].ready, p, compare_sjf);
          } else if (queues[i].strategy == SRT) {
            insert_ordered(queues[i].ready, p, compare_srt);
          } else {
            push_back(queues[i].ready, p);
          }

          p->state = READY;
        } else break;
      }
    }



    /* elegir cola de mayor prioridad con procesos listos */
    int selq = -1;
    for (i = 0; i < nqueues; ++i) {
      if (!empty(queues[i].ready)) { selq = i; break; }
    }

    if (selq == -1) {
      /* no hay listos, avanzar tiempo al próximo arribo */
      int next_arrival = INT_MAX;
      for (i = 0; i < nqueues; ++i) {
        if (!empty(queues[i].arrival)) {
          process *p = (process *)front(queues[i].arrival);
          if (p->arrival_time < next_arrival) next_arrival = p->arrival_time;
        }
      }
      if (next_arrival == INT_MAX) break;
      current_time = next_arrival;
      continue;
    }

    /* tomar siguiente proceso de esa cola */
    for (it = head(queues[selq].ready); it != 0; it = next(it)) {
        process *pp = (process *)it->data;
        printf("[pid=%d name=%s exec=%d rem=%d arr=%d] ",
               pp->pid, pp->name, pp->execution_time, pp->remaining_time, pp->arrival_time);
    }
    printf("\n");

    process *proc = (process *)front(queues[selq].ready);
    pop_front(queues[selq].ready);
    proc->state = RUNNING;

    /* determinar cuánto ejecuta */
    int slice = 0;
    if (queues[selq].strategy == RR) {
      slice = queues[selq].quantum;
      if (slice <= 0) slice = 1;
    } else {
      slice = proc->remaining_time; /* FIFO -> todo */
    }

    int executed = 0;
    for (int t = 0; t < slice; ++t) {
      proc->remaining_time -= 1;
      proc->cpu_time += 1;
      executed += 1;

      /* aumentar espera de todos los que están en ready */
      for (j = 0; j < nqueues; ++j) {
        for (it = head(queues[j].ready); it != 0; it = next(it)) {
          process *pp = (process *)it->data;
          pp->waiting_time += 1;
        }
      }

      current_time += 1;

           /* mover nuevos arrivals (durante la ejecución, dentro del tick-loop) */
      for (j = 0; j < nqueues; ++j) {
        while (!empty(queues[j].arrival)) {
          process *ap = (process *)front(queues[j].arrival);
          if (ap->arrival_time <= current_time) {
            pop_front(queues[j].arrival);

            /* Insertar en ready respetando la estrategia de la cola j */
            if (queues[j].strategy == SJF) {
              insert_ordered(queues[j].ready, ap, compare_sjf);
            } else if (queues[j].strategy == SRT) {
              insert_ordered(queues[j].ready, ap, compare_srt);
            } else {
              push_back(queues[j].ready, ap);
            }

            ap->state = READY;
          } else {
            break;
          }
        }
      } /* fin del for (j) de arrivals */

      /* --- Preempción para SRT (Shortest Remaining Time) ---
         Después de mover todos los arrivals de este tick, comprobamos
         si el primer proceso en la cola ready (selq) es más corto que
         el proceso en ejecución. Si es así, expropiamos. */
      if (queues[selq].strategy == SRT) {
        process *candidate = (process *)front(queues[selq].ready);
        if (candidate != NULL && candidate->remaining_time < proc->remaining_time) {
          /* Reinsertar el proceso en ejecución en la cola ready con orden SRT */
          insert_ordered(queues[selq].ready, proc, compare_srt);
          proc->state = READY;

          /* Guardar fragmento de secuencia igual que en otras preempciones */
          if (last_pid == proc->pid) {
            last_dur += executed;
          } else {
            if (last_pid != -1) {
              si = malloc(sizeof(sequence_item));
              char *buf = malloc(32);
              snprintf(buf, 32, "%d", last_pid);
              si->name = buf;
              si->time = last_dur;
              push_back(sequence, si);
            }
            last_pid = proc->pid;
            last_dur = executed;
          }

          /* Salir del for(t) para pasar a seleccionar el candidato recién llegado */
          break;
        }
      }

      /* si terminó */
      if (proc->remaining_time <= 0) {
        proc->finished_time = current_time;
        proc->state = FINISHED;
        completed++;

        if (last_pid == proc->pid) {
          last_dur += executed;
        } else {
          if (last_pid != -1) {
            si = malloc(sizeof(sequence_item));
            char *buf = malloc(32);
            snprintf(buf, 32, "%d", last_pid);
            si->name = buf;
            si->time = last_dur;
            push_back(sequence, si);
          }
          last_pid = proc->pid;
          last_dur = executed;
        }
        break;
      }

      /* preempción si es RR y hay cola más prioritaria */
      if (queues[selq].strategy == RR) {
        int higher_ready = 0;
        for (j = 0; j < selq; ++j) {
          if (!empty(queues[j].ready)) { higher_ready = 1; break; }
        }
        if (higher_ready) {
          push_back(queues[selq].ready, proc);
          proc->state = READY;
          if (last_pid == proc->pid) last_dur += executed;
          else {
            if (last_pid != -1) {
              si = malloc(sizeof(sequence_item));
              char *buf = malloc(32);
              snprintf(buf, 32, "%d", last_pid);
              si->name = buf;
              si->time = last_dur;
              push_back(sequence, si);
            }
            last_pid = proc->pid;
            last_dur = executed;
          }
          break;
        }
      }

      /* si terminó quantum RR */
      if (queues[selq].strategy == RR && t == slice - 1 && proc->remaining_time > 0) {
        push_back(queues[selq].ready, proc);
        proc->state = READY;
        if (last_pid == proc->pid) last_dur += executed;
        else {
          if (last_pid != -1) {
            si = malloc(sizeof(sequence_item));
            char *buf = malloc(32);
            snprintf(buf, 32, "%d", last_pid);
            si->name = buf;
            si->time = last_dur;
            push_back(sequence, si);
          }
          last_pid = proc->pid;
          last_dur = executed;
        }
        break;
      }
    }
        if (executed > 0) {
      sl = create_slice(CPU, current_time - executed, current_time);
      push_back(proc->slices, sl);
    }

  }
  /* cerrar último fragmento */
  if (last_pid != -1 && last_dur > 0) {
    si = malloc(sizeof(sequence_item));
    char *buf = malloc(32);
    snprintf(buf, 32, "%d", last_pid);
    si->name = buf;
    si->time = last_dur;
    push_back(sequence, si);
  }

  /* imprimir resultados */
  int finish_time = 0, total_wait = 0;
  for (it = head(processes); it != 0; it = next(it)) {
    process *p = (process *)it->data;
    if (p->finished_time > finish_time) finish_time = p->finished_time;
    if (p->waiting_time > 0) total_wait += p->waiting_time;
  }

  printf("Colas de prioridad: %d\n", nqueues);
  printf("Tiempo total de la simulacion: %d unidades de tiempo\n", finish_time);
  printf("Tiempo promedio de espera: %.2f unidades de tiempo\n\n",
         (float)total_wait / (processes->count > 0 ? processes->count : 1));

  printf("# Proceso T.Llegada Tamaño T.Espera T.Finalizacion\n");
  process **arr = malloc(sizeof(process*) * processes->count);
  int idx = 0;
  for (it = head(processes); it != 0; it = next(it)) arr[idx++] = (process *)it->data;

  for (i = 0; i < idx-1; ++i) {
    for (j = i+1; j < idx; ++j) {
      if (arr[i]->pid > arr[j]->pid) {
        process *tmp = arr[i]; arr[i] = arr[j]; arr[j] = tmp;
      }
    }
  }
  for (i = 0; i < idx; ++i) {
    process *p = arr[i];
    int wait_t = (p->waiting_time < 0) ? 0 : p->waiting_time;
    printf("%d %s %d %d %d %d\n", p->pid, p->name,
           p->arrival_time, p->execution_time, wait_t, p->finished_time);
  }
  free(arr);

  printf("\nSecuencia de ejecucion:\n");
  for (it = head(sequence); it != 0; it = next(it)) {
    sequence_item *s = (sequence_item *)it->data;
    printf("%s(%d)", s->name, s->time);
    if (next(it) != 0) printf(" - ");
  }
  printf("\n");
  /* ==== Guardar datos para gnuplot ==== */
  FILE *fplot = fopen("gantt.dat", "w");
  if (fplot) {
    for (it = head(sequence); it != 0; it = next(it)) {
      sequence_item *s = (sequence_item *)it->data;
      int pid = atoi(s->name);
      int start_time = 0;

      /* calcular inicio acumulando tiempos anteriores */
      node_iterator it2;
      for (it2 = head(sequence); it2 != it; it2 = next(it2)) {
        sequence_item *prev = (sequence_item *)it2->data;
        start_time += prev->time;
      }
      int end_time = start_time + s->time;

      fprintf(fplot, "%d %d %d\n", pid, start_time, end_time);
    }
    fclose(fplot);
  }

}

priority_queue *create_queues(int n)
{
  priority_queue *ret;
  int i;

  ret = (priority_queue *)malloc(sizeof(priority_queue) * n);

  for (i = 0; i < n; i++)
  {
    ret[i].strategy = RR; // Por defecto RR
    ret[i].quantum = 0;
    ret[i].arrival = create_list();
    ret[i].ready = create_list();
    ret[i].finished = create_list();
  }

  return ret;
}

void print_queue(priority_queue *queue)
{
  //int i;
  node_iterator ptr;

  printf("%s q=",
         (queue->strategy == RR) ? "RR" : ((queue->strategy == FIFO) ? "FIFO" : ((queue->strategy == SJF) ? "SJF" : ((queue->strategy == SRT) ? "SRT" : "UNKNOWN"))));
  printf("%d ", queue->quantum);

  printf("ready (%d): { ", queue->ready->count);

  for (ptr = head(queue->ready); ptr != 0; ptr = next(ptr))
  {
    print_process((process *)ptr->data);
  }

  printf("} \n");

  printf("arrival (%d): { ", queue->arrival->count);

  for (ptr = head(queue->arrival); ptr != 0; ptr = next(ptr))
  {
    print_process((process *)ptr->data);
  }

  printf("} \n");

  printf("finished (%d): { ", queue->finished->count);

  for (ptr = head(queue->finished); ptr != 0; ptr = next(ptr))
  {
    print_process((process *)ptr->data);
  }
  printf("}\n");
}

int compare_arrival(void *const a, void *const b)
{
  process *p1;
  process *p2;

  p1 = (process *)a;
  p2 = (process *)b;

  // printf("Comparing %s to %s : %d %d\n", p1->name, p2->name, p1->arrival_time, p2->arrival_time);

  return p2->arrival_time - p1->arrival_time;
}

int compare_sjf(void *const a, void *const b)
{
  process *p1 = (process *)a;
  process *p2 = (process *)b;

  /* Para insert_ordered de este proyecto:
     - debe devolver >0 cuando 'a' deba ir ANTES que 'b'
     (la función insert_ordered avanza mientras compare(data, aux) <= 0)
     Por tanto devolvemos (b - a) para que el proceso más corto quede primero. */

  /* comparar por tiempo restante (más corto primero) */
  if (p1->remaining_time != p2->remaining_time)
    return p2->remaining_time - p1->remaining_time;

  /* desempate: quien llegó primero (menor arrival_time primero) */
  if (p1->arrival_time != p2->arrival_time)
    return p2->arrival_time - p1->arrival_time;

  /* desempate final: pid menor primero */
  return p2->pid - p1->pid;
}



int compare_srt(void *const a, void *const b)
{
  process *p1 = (process *)a;
  process *p2 = (process *)b;

  /* Para insert_ordered de este proyecto: devolver >0 cuando 'a' deba ir ANTES que 'b'.
     Queremos que el proceso con menor remaining_time quede al frente. */

  /* comparar por tiempo restante (más corto primero) */
  if (p1->remaining_time != p2->remaining_time)
    return p2->remaining_time - p1->remaining_time;

  /* desempate: quien llegó primero (menor arrival_time primero) */
  if (p1->arrival_time != p2->arrival_time)
    return p2->arrival_time - p1->arrival_time;

  /* desempate final por pid menor primero */
  return p2->pid - p1->pid;
}



process *create_process(char *name, int arrival_time, int execution_time)
{

  process *p;

  // Reservar memoria para el proceso
  p = (process *)malloc(sizeof(process));

  memset(p, 0, sizeof(process));
  strcpy(p->name, name);
  p->arrival_time = arrival_time;
  p->execution_time = execution_time;
  p->priority = -1;
  p->waiting_time = 0;
  p->remaining_time = p->execution_time;
  p->finished_time = -1;
  p->cpu_time = 0;
  p->state = LOADED;
  p->slices = create_list();

  return p;
}

void restart_process(process *p)
{

  p->waiting_time = 0;
  p->finished_time = -1;
  p->remaining_time = p->execution_time;
  p->state = LOADED;
  clear_list(p->slices, 1);
}

void print_slices(process *p)
{
  node_iterator it;
  slice *s;

  for (it = head(p->slices); it != 0; it = next(it))
  {
    s = it->data;
    printf("%s %d -> %d ", (s->type == CPU ? "CPU" : "WAIT"), s->from, s->to);
  }
}

void print_process(process *p)
{
  if (p == 0)
  {
    return;
  }
  printf("(%s arrival:%d execution:%d finished:%d waiting:%d ",
         p->name, p->arrival_time, p->execution_time, p->finished_time, p->waiting_time);
  // UNDEFINED, LOADED, READY, RUNNING, FINISHED
  printf("%s )\n", (p->state == READY) ? "ready" : (p->state == LOADED) ? "loaded"
                                               : (p->state == FINISHED) ? "finished"
                                                                        : "unknown");
}

void prepare(list *processes, priority_queue *queues, int nqueues)
{
  int i;
  process *p;
  node_iterator it;

  /* Limpiar las colas de prioridad */

  for (i = 0; i < nqueues; i++)
  {
    // printf("Clearing queue %d\n", i);
    if (queues[i].ready != 0)
    {
      clear_list(queues[i].ready, 0);
      queues[i].ready = create_list();
    }
    if (queues[i].arrival != 0)
    {
      clear_list(queues[i].arrival, 0);
      queues[i].arrival = create_list();
    }
    if (queues[i].finished != 0)
    {
      clear_list(queues[i].finished, 0);
      queues[i].finished = create_list();
    }
  }

  /* Inicializar la informacion de los procesos en la lista de procesos */
  for (it = head(processes); it != 0; it = next(it))
  {
    p = (process *)it->data;
    restart_process(p);
    insert_ordered(queues[p->priority].arrival, p, compare_arrival);
  }

  printf("Prepared queues:\n");
  for (i=0; i<nqueues; i++) {
    print_queue(&queues[i]);
  }
}

int process_arrival(int now, priority_queue *queues, int nqueues)
{
  int i;
  process *p;
  //process *aux;
  int queue_processed;
  int total;

  // Procesar llegadas.
  total = 0;
  for (i = 0; i < nqueues; i++)
  {

    // printf("Queue %d\n", i);
    if (empty(queues[i].arrival))
    {
      // Pasar a la siguiente cola.
      continue;
    }

    queue_processed = 0;
    do
    {
      // Procesar las llegadas de nuevos procesos
      p = front(queues[i].arrival);

      if (p == 0)
      {
        queue_processed = 1;
        continue;
      }

      // Ignorar el proceso si no es momento de llevarlo a la cola de listos
      if (p->arrival_time > now)
      {
        queue_processed = 1;
        continue;
      }

      printf("[%d] Process %s arrived at %d.\n", now, p->name, p->arrival_time);
      p->state = READY;
      p->waiting_time = now - p->arrival_time;

      // Dibujar la linea del tiempo de espera
      if (p->waiting_time > 0)
      {
        push_back(p->slices, create_slice(WAIT, p->arrival_time, now));
      }

      total++;

      if (queues[i].strategy == SJF)
      {
        // Para SJF y SRT, el proceso se inserta de acuerdo con el tiempo faltante
        insert_ordered(queues[i].ready, p, compare_sjf);
      }
      else if (queues[i].strategy == SJF || queues[i].strategy == SRT)
      {
        // Para SJF y SRT, el proceso se inserta de acuerdo con el tiempo faltante
        insert_ordered(queues[i].ready, p, compare_srt);
      }
      else
      {
        // Para los demas algoritmos, el nuevo proceso se inserta al final de la cola de listos
        push_back(queues[i].ready, p);
      }

      // Quitar el proceso de la cola de llegadas
      pop_front(queues[i].arrival);

    } while (!queue_processed);
  }
  // Retorna el numero de procesos que se pasaron a las colas de listos
  return total;
}

int get_next_arrival(priority_queue *queues, int nqueues)
{
  int ret;
  process *p;
  int i;
  int arrival_time;
  //int min_time;

  ret = INT_MAX;
  arrival_time = ret;

  for (i = 0; i < nqueues; i++)
  {
    // Revisar el primer proceso en la cola de listos
    p = front(queues[i].arrival);
    if (p != 0)
    {
      arrival_time = p->arrival_time;
      ret = min(ret, arrival_time);
    }
  }

  // printf("Next arrival : %d\n", ret);

  if (ret == INT_MAX)
  {
    ret = -1;
  }

  return ret;
}

int get_ready_count(priority_queue *queues, int nqueues)
{
  int ret;
  int i;

  ret = 0;

  for (i = 0; i < nqueues; i++)
  {
    ret = ret + queues[i].ready->count;
  }
  return ret;
}

int max_scheduling_time(list *processes)
{
  //int process_total;
  node_iterator it;
  process *p;
  int max;

  max = 0;

  // Calcular el tiempo como la suma de los tiempos de ejecucion de los procesos.
  for (it = head(processes); it != 0; it = next(it))
  {
    p = (process *)it->data;
    // Sumar el tiempo total de CPU y lock
    if (p->finished_time > max)
    {
      max = p->finished_time;
    }
  }

  return max;
}

void add_waiting_time(list *processes, process *current_process, int current_time, int current_slice)
{
  node_iterator it;
  process *p;
  for (it = head(processes); it != 0; it = next(it))
  {
    p = (process *)it->data;
    if (p != current_process && p->state == READY)
    {
      p->waiting_time += current_slice;
      push_back(p->slices, create_slice(WAIT, current_time, current_time + current_slice));
    }
  }
}

slice *create_slice(slice_type type, int from, int to)
{
  slice *s;

  s = (slice *)malloc(sizeof(slice));
  s->type = type;
  s->from = from;
  s->to = to;
  return s;
}
