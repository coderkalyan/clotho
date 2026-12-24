// 21.4.1: loading an address of an associative array creates the element if
// it does not exist. The other elements stay.
module test;
  logic [7:0] mem [int];
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_read.txt", "w");
    $fdisplay(fd, "@2 22 33");
    $fdisplay(fd, "@100 44");
    $fclose(fd);
    mem[2] = 8'hee;
    mem[7] = 8'hdd;
    $readmemh("memory_files_assoc_read.txt", mem);
    $display("elements %0d", mem.num());
    foreach (mem[i]) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
