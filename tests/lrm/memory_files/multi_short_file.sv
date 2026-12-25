// 21.4.3: a file without addresses that ends inside a row stops the load
// there, and the words after it keep their values.
module test;
  logic [7:0] mem [0:2][0:1] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_multi_short_file.txt", "w");
    $fdisplay(fd, "00 01 10");
    $fclose(fd);
    $readmemh("memory_files_multi_short_file.txt", mem);
    for (int i = 0; i <= 2; i++) $display("mem[%0d]: %h %h", i, mem[i][0], mem[i][1]);
  end
endmodule
