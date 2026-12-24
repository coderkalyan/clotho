// 21.4, 21.4.1: a file address that does not fit the index type is an error,
// not an address cut to its low bits.
module test;
  logic [7:0] mem [byte];
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_address_too_wide.txt", "w");
    $fdisplay(fd, "@5 55 @1ff 11");
    $fclose(fd);
    $readmemh("memory_files_assoc_address_too_wide.txt", mem);
    $display("elements %0d", mem.num());
    foreach (mem[i]) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
