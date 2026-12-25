// 21.4: the file name may be an expression of type string.
module test;
  logic [7:0] mem [0:1];
  string base = "memory_files_filename_string";
  int fd;
  initial begin
    fd = $fopen("memory_files_filename_string.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    $readmemh({base, ".txt"}, mem);
    $display("%h %h", mem[0], mem[1]);
  end
endmodule
