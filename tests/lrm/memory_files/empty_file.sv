// 21.4: a file with nothing but a comment loads nothing.
module test;
  logic [7:0] mem [0:1] = '{default: 8'hee};
  logic [7:0] sparse [int];
  int fd;
  initial begin
    fd = $fopen("memory_files_empty_file.txt", "w");
    $fdisplay(fd, "// no words");
    $fclose(fd);
    $readmemh("memory_files_empty_file.txt", mem);
    $display("fixed: %h %h", mem[0], mem[1]);
    $readmemh("memory_files_empty_file.txt", sparse);
    $display("associative: elements %0d", sparse.num());
  end
endmodule
