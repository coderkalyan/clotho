// 15.2, 8.4: an element of a queue or an array holds a handle like any variable,
// and the methods called on it act on the object it refers to.
module top;
  semaphore sem = new(2);
  semaphore sem_queue [$];
  semaphore sem_array [2];
  mailbox #(int) box = new;
  mailbox #(int) box_queue [$];
  int sent = 7;

  initial begin
    sem_queue.push_back(sem);
    $display("semaphore in a queue, two keys: %0d", sem_queue[0].try_get(2) > 0);
    $display("the original, a key: %0d", sem.try_get() > 0);

    box_queue.push_back(box);
    $display("mailbox in a queue, try_put: %0d", box_queue[0].try_put(sent) > 0);
    $display("the original, num: %0d", box.num());

    foreach (sem_array[i]) sem_array[i] = new(1);
    $display("element 0, a key: %0d", sem_array[0].try_get() > 0);
    $display("element 0, another: %0d", sem_array[0].try_get() > 0);
    $display("element 1, a key: %0d", sem_array[1].try_get() > 0);
  end
endmodule
