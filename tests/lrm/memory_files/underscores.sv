// 21.4, 5.7.1: underscores are ignored, in a number and in an address.
module test;
  logic [15:0] mem [0:1];
  logic [15:0] high [15:17];
  int fd;
  initial begin
    fd = $fopen("memory_files_underscores.txt", "w");
    $fdisplay(fd, "12_34 5_6__78_");
    $fclose(fd);
    $readmemh("memory_files_underscores.txt", mem);
    $display("numbers: %h %h", mem[0], mem[1]);
    fd = $fopen("memory_files_underscores_address.txt", "w");
    $fdisplay(fd, "@1_0 1616 @f 1515 @1_1 1717");
    $fclose(fd);
    $readmemh("memory_files_underscores_address.txt", high);
    $display("addresses: %h %h %h", high[15], high[16], high[17]);
  end
endmodule
