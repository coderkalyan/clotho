// 21.4: addresses in the file are hexadecimal, in either case, also for
// $readmemb. No address here is the one that loading would reach by itself.
module test;
  logic [3:0] mem [14:17];
  int fd;
  initial begin
    fd = $fopen("memory_files_file_address_hex.txt", "w");
    $fdisplay(fd, "@10 0100");
    $fdisplay(fd, "@E 0001");
    $fdisplay(fd, "@11 1000");
    $fdisplay(fd, "@f 0010");
    $fclose(fd);
    $readmemb("memory_files_file_address_hex.txt", mem);
    for (int i = 14; i <= 17; i++) $display("mem[%0d]=%b", i, mem[i]);
  end
endmodule
