// 21.4, 5.9: the file name may be held in an integral variable, which is
// zero-filled on the left when it is wider than the name.
module test;
  logic [7:0] mem [0:1];
  logic [8*64-1:0] name = "memory_files_filename_integral.txt";
  int fd;
  initial begin
    fd = $fopen("memory_files_filename_integral.txt", "w");
    $fdisplay(fd, "11 22");
    $fclose(fd);
    $readmemh(name, mem);
    $display("%h %h", mem[0], mem[1]);
  end
endmodule
