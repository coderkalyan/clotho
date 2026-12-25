// 21.4: an address in the file is an address of the memory, not an offset
// from the start address.
module test;
  logic [7:0] mem [0:5] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_file_address_with_start.txt", "w");
    $fdisplay(fd, "@3 33 @2 22 @4 44 55");
    $fclose(fd);
    $readmemh("memory_files_file_address_with_start.txt", mem, 2);
    for (int i = 0; i <= 5; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
