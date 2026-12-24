// 21.4, 21.4.1: without any address, loading an associative array starts at 0,
// not at its lowest element or the lowest value of the index type.
module test;
  logic [7:0] mem [int];
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_no_address.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    mem[5] = 8'hee;
    $readmemh("memory_files_assoc_no_address.txt", mem);
    $display("elements %0d", mem.num());
    foreach (mem[i]) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
