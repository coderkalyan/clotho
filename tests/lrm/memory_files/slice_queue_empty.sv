// 21.4, 7.10.1: a queue slice whose first bound is above its second is empty,
// so loading it changes nothing.
module test;
  logic [7:0] q [$];
  int fd;
  initial begin
    fd = $fopen("memory_files_slice_queue_empty.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    repeat (4) q.push_back(8'hee);
    $readmemh("memory_files_slice_queue_empty.txt", q[3:1]);
    $display("size %0d, %h %h %h %h", q.size(), q[0], q[1], q[2], q[3]);
  end
endmodule
