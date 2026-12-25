// 21.4: memory_name may be a slice, and loading fills the slice only.
module test;
  logic [7:0] mem [0:5] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_slice_read.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    $readmemh("memory_files_slice_read.txt", mem[2:4]);
    for (int i = 0; i <= 5; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
