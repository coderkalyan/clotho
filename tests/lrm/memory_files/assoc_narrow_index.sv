// 21.4, 7.8.4: loading an associative array stops at the highest value of its
// index type and does not wrap to 0.
module test;
  logic [7:0] mem [bit [3:0]];
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_narrow_index.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    mem[15] = 8'hee;
    $readmemh("memory_files_assoc_narrow_index.txt", mem, 14);
    $display("elements %0d", mem.num());
    foreach (mem[i]) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
