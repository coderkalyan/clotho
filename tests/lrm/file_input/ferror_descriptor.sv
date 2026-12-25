// 21.3.7: $ferror reports the most recent operation on the descriptor it is
// given; a later operation on another one does not matter.
module top;
  integer f1, f2, code, errno;
  string s;
  initial begin
    f1 = $fopen("file_input_ferror_descriptor.txt", "w");
    $fwrite(f1, "abc");
    $fclose(f1);
    f1 = $fopen("file_input_ferror_descriptor.txt", "r");
    f2 = $fopen("file_input_ferror_descriptor.txt", "r");
    code = $fseek(f1, -1, 0);
    code = $fgetc(f2);
    errno = $ferror(f1, s); $display("first %0d %0d", errno != 0, s.len() > 0);
    errno = $ferror(f2, s); $display("second %0d [%s]", errno, s);
    $fclose(f1);
    $fclose(f2);
  end
endmodule
