// 21.4, 21.4.1: an address in the file has as many digits as the index needs,
// here more than 32 bits.
module test;
  logic [7:0] mem [bit [39:0]];
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_wide_index.txt", "w");
    $fdisplay(fd, "@1000000001 11");
    $fclose(fd);
    $readmemh("memory_files_assoc_wide_index.txt", mem);
    $display("elements %0d", mem.num());
    foreach (mem[i]) $display("mem[%h]=%h", i, mem[i]);
  end
endmodule
