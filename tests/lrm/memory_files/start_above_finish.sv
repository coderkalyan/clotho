// 21.4: a start address above the finish address loads downward.
module test;
  logic [7:0] mem [0:5] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_start_above_finish.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    $readmemh("memory_files_start_above_finish.txt", mem, 3, 1);
    for (int i = 0; i <= 5; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
