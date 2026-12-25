// 21.4.1: loading a dynamic array never changes its size, whether the file has
// more words than it has elements or fewer.
module test;
  logic [7:0] mem [];
  int fd;
  initial begin
    fd = $fopen("memory_files_dynamic_no_resize.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    mem = new[2];
    $readmemh("memory_files_dynamic_no_resize.txt", mem);
    $display("longer file: size %0d, %h %h", mem.size(), mem[0], mem[1]);
    mem = new[4];
    mem[3] = 8'hee;
    $readmemh("memory_files_dynamic_no_resize.txt", mem);
    $display("shorter file: size %0d, %h %h %h %h",
             mem.size(), mem[0], mem[1], mem[2], mem[3]);
  end
endmodule
