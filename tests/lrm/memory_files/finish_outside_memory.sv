// 21.4: a finish address outside a whole memory is the same error when the call
// executes, also for constant arguments: nothing is loaded and the run continues.
// The file has as many numbers as there are addresses from start to finish.
module test;
  logic [7:0] mem [0:3] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_finish_outside_memory.txt", "w");
    $fdisplay(fd, "11 22 33 44 55");
    $fclose(fd);
    $readmemh("memory_files_finish_outside_memory.txt", mem, 1, 5);
    for (int i = 0; i <= 3; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
