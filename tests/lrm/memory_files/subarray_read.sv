// 21.4: an indexed subarray may be loaded, and only it is. The addresses in
// the file are indices of its own dimension.
module test;
  logic [7:0] mem [0:2][4:6] = '{default: 8'hee};
  int row = 1;
  int fd;
  initial begin
    fd = $fopen("memory_files_subarray_read.txt", "w");
    $fdisplay(fd, "@5 55 @4 44 @6 66");
    $fclose(fd);
    $readmemh("memory_files_subarray_read.txt", mem[row]);
    for (int i = 0; i <= 2; i++)
      $display("mem[%0d]: %h %h %h", i, mem[i][4], mem[i][5], mem[i][6]);
  end
endmodule
