// 21.4.1, 21.5.3, 7.8.1: an associative array with a wildcard index has
// integral indices, so it can be loaded and written.
module test;
  logic [7:0] mem [*];
  logic [7:0] back [int];
  int fd;
  initial begin
    fd = $fopen("memory_files_assoc_wildcard.txt", "w");
    $fdisplay(fd, "@5 55 @100 44");
    $fclose(fd);
    $readmemh("memory_files_assoc_wildcard.txt", mem);
    $display("loaded: elements %0d, %h %h", mem.num(), mem[5], mem[256]);
    $writememh("memory_files_assoc_wildcard_out.txt", mem);
    $readmemh("memory_files_assoc_wildcard_out.txt", back);
    $display("written: elements %0d, %h %h", back.num(), back[5], back[256]);
  end
endmodule
