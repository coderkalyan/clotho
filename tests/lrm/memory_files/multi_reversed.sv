// 21.4.3: each dimension goes from its low to its high address, also when it
// is declared the other way.
module test;
  logic [7:0] mem [1:0][5:3];
  int fd;
  initial begin
    fd = $fopen("memory_files_multi_reversed.txt", "w");
    $fdisplay(fd, "03 04 05 13 14 15");
    $fclose(fd);
    $readmemh("memory_files_multi_reversed.txt", mem);
    for (int i = 0; i <= 1; i++)
      for (int j = 3; j <= 5; j++) $display("mem[%0d][%0d]=%h", i, j, mem[i][j]);
  end
endmodule
