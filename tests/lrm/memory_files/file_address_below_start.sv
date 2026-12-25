// 21.4: a start address alone gives the range up to the highest address, so a
// file address below it is an error that ends the load.
module test;
  logic [7:0] mem [0:7] = '{default: 8'hee};
  int fd;
  initial begin
    fd = $fopen("memory_files_file_address_below_start.txt", "w");
    $fdisplay(fd, "44 @2 22 @5 55");
    $fclose(fd);
    $readmemh("memory_files_file_address_below_start.txt", mem, 4);
    $display("before the bad address: %h", mem[4]);
    $display("at the bad address: %h", mem[2]);
    $display("after the bad address: %h", mem[5]);
  end
endmodule
