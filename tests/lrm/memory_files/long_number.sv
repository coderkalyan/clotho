// 21.4, 5.7.1, 10.7: a number too long for the word loses its high bits, also
// for a 2-state integer, and also when only part of its first digit fits.
module test;
  logic [7:0] mem [0:1];
  byte small_int [0:0];
  logic [32:0] odd [0:0];
  int fd;
  initial begin
    fd = $fopen("memory_files_long_number.txt", "w");
    $fdisplay(fd, "1a5 22");
    $fclose(fd);
    $readmemh("memory_files_long_number.txt", mem);
    $display("logic [7:0]: %h %h", mem[0], mem[1]);
    fd = $fopen("memory_files_long_number_byte.txt", "w");
    $fdisplay(fd, "1ff");
    $fclose(fd);
    $readmemh("memory_files_long_number_byte.txt", small_int);
    $display("byte: %h", small_int[0]);
    fd = $fopen("memory_files_long_number_odd.txt", "w");
    $fdisplay(fd, "z00000001");
    $fclose(fd);
    $readmemh("memory_files_long_number_odd.txt", odd);
    $display("logic [32:0]: %h", odd[0]);
  end
endmodule
