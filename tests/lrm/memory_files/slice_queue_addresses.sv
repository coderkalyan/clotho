// 21.4, 7.10.1: the addresses of a queue slice are the queue's own indices, in the
// arguments and in the file. A slice that goes past the end stops at the last
// element.
module test;
  logic [7:0] q [$];
  int fd;
  task show(string label);
    $display("%s: size %0d, %h %h %h %h %h %h", label, q.size(), q[0], q[1], q[2], q[3], q[4], q[5]);
  endtask
  initial begin
    fd = $fopen("memory_files_slice_queue_addresses_1.txt", "w");
    $fdisplay(fd, "aa bb");
    $fclose(fd);
    fd = $fopen("memory_files_slice_queue_addresses_2.txt", "w");
    $fdisplay(fd, "@4 cc");
    $fclose(fd);
    repeat (6) q.push_back(8'hee);
    $readmemh("memory_files_slice_queue_addresses_1.txt", q[2:4], 3);
    show("start");
    for (int i = 0; i < 6; i++) q[i] = 8'hee;
    $readmemh("memory_files_slice_queue_addresses_2.txt", q[2:4]);
    show("file address");
    for (int i = 0; i < 6; i++) q[i] = 8'hee;
    $readmemh("memory_files_slice_queue_addresses_1.txt", q[3:9], 4);
    show("past the end");
  end
endmodule
