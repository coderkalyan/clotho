// 21.4: with a slice, start and finish addresses and the addresses in the file
// are indices of the array, not offsets into the slice.
module test;
  logic [7:0] mem [0:7] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_slice_start_finish.txt", "w");
    $fdisplay(fd, "33 @5 55");
    $fclose(fd);
    $readmemh("memory_files_slice_start_finish.txt", mem[2:6], 3, 5);
    for (int i = 0; i <= 7; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
