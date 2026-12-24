// 21.4: the slice may be of the first dimension, the rightmost one given in
// the name, and then selects whole rows.
module test;
  logic [7:0] mem [0:3][0:1] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_slice_of_rows.txt", "w");
    $fdisplay(fd, "10 11 20 21");
    $fclose(fd);
    $readmemh("memory_files_slice_of_rows.txt", mem[1:2]);
    for (int i = 0; i <= 3; i++) $display("mem[%0d]: %h %h", i, mem[i][0], mem[i][1]);
  end
endmodule
