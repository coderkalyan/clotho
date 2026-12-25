// 21.4: loading keeps going downward after an address in the file when the
// start address is above the finish address.
module test;
  logic [7:0] mem [0:5];
  int fd;
  initial begin
    fd = $fopen("memory_files_file_address_descending.txt", "w");
    $fdisplay(fd, "@3 33 22");
    $fdisplay(fd, "@5 55 44");
    $fdisplay(fd, "@1 11 00");
    $fclose(fd);
    $readmemh("memory_files_file_address_descending.txt", mem, 5, 0);
    for (int i = 0; i <= 5; i++) $display("mem[%0d]=%h", i, mem[i]);
  end
endmodule
