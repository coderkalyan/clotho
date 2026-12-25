// 21.4: with the higher dimensions indexed, the last one given may be a
// slice.
module test;
  logic [7:0] mem [0:1][0:3] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_slice_of_row.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    $readmemh("memory_files_slice_of_row.txt", mem[1][1:2]);
    for (int i = 0; i <= 1; i++)
      $display("mem[%0d]: %h %h %h %h", i, mem[i][0], mem[i][1], mem[i][2], mem[i][3]);
  end
endmodule
