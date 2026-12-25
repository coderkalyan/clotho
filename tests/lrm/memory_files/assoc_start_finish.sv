// 21.4, 21.4.1: start and finish addresses work for an associative array, here
// downward, and the elements in the range are created.
module test;
  logic [7:0] mem [int];
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_start_finish.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    $readmemh("memory_files_assoc_start_finish.txt", mem, 7, 5);
    $display("elements %0d", mem.num());
    foreach (mem[i]) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
