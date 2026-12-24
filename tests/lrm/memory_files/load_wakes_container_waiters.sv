// 21.4.1, 9.4.2: a load wakes what waits on an element of a queue or of an
// associative array, and only when the value changes.
module test;
  logic [7:0] q [$] = '{8'h00, 8'h00};
  logic [7:0] a [int] = '{5: 8'h00};
  int q_events, a_events;
  bit q_waited, a_waited;
  int fd;

  always @(q[1]) q_events++;
  always @(a[5]) a_events++;
  initial begin
    wait (q[1] == 8'h22);
    q_waited = 1;
  end
  initial begin
    wait (a[5] == 8'h11);
    a_waited = 1;
  end

  initial begin
    fd = $fopen("memory_files_load_wakes_container_waiters.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    #1;
    $readmemh("memory_files_load_wakes_container_waiters.txt", q);
    $readmemh("memory_files_load_wakes_container_waiters.txt", a, 5, 6);
    #1;
    $display("queue: wait %b, event control %0d", q_waited, q_events);
    $display("associative: wait %b, event control %0d", a_waited, a_events);
    $readmemh("memory_files_load_wakes_container_waiters.txt", q);
    $readmemh("memory_files_load_wakes_container_waiters.txt", a, 5, 6);
    #1;
    $display("same values again: %0d %0d", q_events, a_events);
  end
endmodule
