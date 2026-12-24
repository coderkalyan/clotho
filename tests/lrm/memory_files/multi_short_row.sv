// 21.4.3: where the file has too few words for a row before the next address,
// the rest of the row keeps its values, and the next row starts at its low end.
module test;
  logic [7:0] mem [0:2][0:2] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_multi_short_row.txt", "w");
    $fdisplay(fd, "@0 00");
    $fdisplay(fd, "@1 10 11 12 20 21 22");
    $fclose(fd);
    $readmemh("memory_files_multi_short_row.txt", mem);
    for (int i = 0; i <= 2; i++)
      $display("mem[%0d]: %h %h %h", i, mem[i][0], mem[i][1], mem[i][2]);
  end
endmodule
