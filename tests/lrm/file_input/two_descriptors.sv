// 21.3.4.1, 21.3.5, 21.3.8: the pushed back character, the position and the EOF
// state belong to one descriptor, also when two are open on the same file.
module top;
  integer f1, f2, code;
  initial begin
    f1 = $fopen("file_input_two_descriptors.txt", "w");
    $fwrite(f1, "abc");
    $fclose(f1);
    f1 = $fopen("file_input_two_descriptors.txt", "r");
    f2 = $fopen("file_input_two_descriptors.txt", "r");
    code = $fgetc(f1);       $display("first %0d", code);
    code = $ungetc("Q", f1); $display("ungetc first %0d", code);
    code = $fgetc(f2);       $display("second %0d", code);
    code = $fgetc(f1);       $display("first %0d", code);
    code = $fgetc(f1);       $display("first %0d", code);
    code = $fgetc(f1);       $display("first %0d", code);
    code = $fgetc(f1);       $display("first %0d", code);
    code = $feof(f1);        $display("feof first %0d", code != 0);
    code = $feof(f2);        $display("feof second %0d", code != 0);
    code = $fgetc(f2);       $display("second %0d", code);
    $fclose(f1);
    $fclose(f2);
  end
endmodule
