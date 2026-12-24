// 21.4.3: the order holds for more than two dimensions.
module test;
  logic [11:0] mem [0:1][0:1][5:6];
  int fd;
  initial begin
    fd = $fopen("memory_files_multi_three_dimensions.txt", "w");
    $fdisplay(fd, "005 006 015 016");
    $fdisplay(fd, "105 106 115 116");
    $fclose(fd);
    $readmemh("memory_files_multi_three_dimensions.txt", mem);
    for (int i = 0; i <= 1; i++)
      for (int j = 0; j <= 1; j++)
        for (int k = 5; k <= 6; k++)
          $display("mem[%0d][%0d][%0d]=%h", i, j, k, mem[i][j][k]);
  end
endmodule
