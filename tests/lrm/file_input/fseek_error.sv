// 21.3.5: $fseek returns -1 if it cannot reposition the file: for an operation
// other than 0, 1 and 2, which leaves the position alone, and for a new position
// before the beginning.
module top;
  integer fd, code;
  initial begin
    fd = $fopen("file_input_fseek_error.txt", "w");
    $fwrite(fd, "abc");
    $fclose(fd);
    fd = $fopen("file_input_fseek_error.txt", "r");
    code = $fseek(fd, 1, 0);
    code = $fseek(fd, 0, 3);  $display("operation %0d", code);
    code = $fgetc(fd);        $display("next %c", code);
    code = $fseek(fd, -1, 0); $display("beginning %0d", code);
    code = $fseek(fd, -4, 2); $display("end %0d", code);
    $fclose(fd);
  end
endmodule
