// 21.3.4.1, 21.3.4.3, 21.3.5: on a closed descriptor these functions return -1.
module top;
  integer fd, code, n;
  initial begin
    fd = $fopen("file_input_closed_descriptor.txt", "w");
    $fwrite(fd, "123");
    $fclose(fd);
    fd = $fopen("file_input_closed_descriptor.txt", "r");
    $fclose(fd);
    n = 99;
    code = $ungetc("X", fd);     $display("ungetc %0d", code);
    code = $fscanf(fd, "%d", n); $display("fscanf %0d %0d", code, n);
    code = $ftell(fd);           $display("ftell %0d", code);
    code = $fseek(fd, 1, 0);     $display("fseek %0d", code);
    code = $rewind(fd);          $display("rewind %0d", code);
  end
endmodule
