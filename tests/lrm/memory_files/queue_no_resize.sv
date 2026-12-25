// 21.4.1: loading a queue never changes its size, whether the file has more
// words than it has elements, an address just past the end, or fewer words.
module test;
  logic [7:0] mem [$];
  int fd;
  initial begin
    fd = $fopen("memory_files_queue_no_resize.txt", "w");
    $fdisplay(fd, "11 22 33");
    $fclose(fd);
    repeat (2) mem.push_back(8'hee);
    $readmemh("memory_files_queue_no_resize.txt", mem);
    $display("longer file: size %0d, %h %h", mem.size(), mem[0], mem[1]);
    repeat (2) mem.push_back(8'hee);
    $readmemh("memory_files_queue_no_resize.txt", mem);
    $display("shorter file: size %0d, %h %h %h %h",
             mem.size(), mem[0], mem[1], mem[2], mem[3]);
    fd = $fopen("memory_files_queue_no_resize_address.txt", "w");
    $fdisplay(fd, "@4 55");
    $fclose(fd);
    $readmemh("memory_files_queue_no_resize_address.txt", mem);
    $display("address past the end: size %0d", mem.size());
  end
endmodule
