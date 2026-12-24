// 21.3.4.4: $fread returns the number of characters read, also when the file
// ends early or has already ended. A variable or memory word filled in part gets
// the bytes from its most significant end and zeros after them; later words keep
// their values.
module top;
  integer fd, code;
  logic [31:0] v;
  logic [15:0] m [0:2];
  initial begin
    fd = $fopen("file_input_fread_short.txt", "wb");
    $fwrite(fd, "ABC");
    $fclose(fd);
    fd = $fopen("file_input_fread_short.txt", "rb");
    v = 32'hffffffff;
    code = $fread(v, fd); $display("variable %0d %h", code, v);
    code = $fread(v, fd); $display("at end %0d", code);
    code = $rewind(fd);
    m = '{default: 16'h2e2e};
    code = $fread(m, fd); $display("memory %0d %h %h %h", code, m[0], m[1], m[2]);
    $fclose(fd);
  end
endmodule
