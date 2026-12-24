// 21.4: a start address outside the bounds of the slice is an error, even where the
// memory has that address, and nothing is loaded. The file has as many numbers as
// there are addresses from start to the end of the slice.
module test;
  logic [7:0] mem [0:7] = '{default: 8'hee};
  int fd, start;
  initial begin
    fd = $fopen("memory_files_slice_start_outside.txt", "w");
    $fdisplay(fd, "11 22 33 44 55");
    $fclose(fd);
    start = 1;
    $readmemh("memory_files_slice_start_outside.txt", mem[2:5], start);
    for (int i = 0; i <= 7; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
