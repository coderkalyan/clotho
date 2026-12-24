// 21.4, 21.3.4.4, 9.4.2, 9.4.3: loading a queue slice or a dynamic array, by $readmemh or
// $fread, wakes what waits on an element that changes, and nothing else.
module test;
  logic [7:0] q [$] = '{8'h00, 8'h00, 8'h00, 8'h00};
  logic [7:0] d [] = '{8'h00, 8'h00};
  int q1_events, q3_events, d1_events;
  bit q_waited, d_waited;
  int fd, code;

  always @(q[1]) q1_events++;
  always @(q[3]) q3_events++;
  always @(d[1]) d1_events++;
  initial begin
    wait (q[2] == 8'h22);
    q_waited = 1;
  end
  initial begin
    wait (d[1] == 8'h22);
    d_waited = 1;
  end

  initial begin
    fd = $fopen("memory_files_load_wakes_slice_waiters.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    fd = $fopen("memory_files_load_wakes_slice_waiters.bin", "wb");
    $fwrite(fd, "AB");
    $fclose(fd);
    #1;
    $readmemh("memory_files_load_wakes_slice_waiters.txt", q[1:2]);
    $readmemh("memory_files_load_wakes_slice_waiters.txt", d);
    #1;
    $display("wait: %b %b", q_waited, d_waited);
    $display("event control: %0d %0d %0d", q1_events, q3_events, d1_events);
    $readmemh("memory_files_load_wakes_slice_waiters.txt", q[1:2]);
    $readmemh("memory_files_load_wakes_slice_waiters.txt", d);
    #1;
    $display("same values again: %0d %0d %0d", q1_events, q3_events, d1_events);
    fd = $fopen("memory_files_load_wakes_slice_waiters.bin", "rb");
    code = $fread(q[1:2], fd);
    code = $rewind(fd);
    code = $fread(d, fd);
    $fclose(fd);
    #1;
    $display("$fread: %0d %0d %0d, %h %h", q1_events, q3_events, d1_events, q[1], d[1]);
  end
endmodule
