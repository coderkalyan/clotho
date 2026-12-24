// $fopen with a type returns a descriptor with bit 31 set, other than the three
// pre-opened ones.
module fd_value;
  logic [31:0] a, b;

  initial begin
    a = $fopen("file_output_and_string_formatting_fd_value_a.txt", "w");
    b = $fopen("file_output_and_string_formatting_fd_value_b.txt", "w");
    $display("bit 31: %b %b", a[31], b[31]);
    $display("not pre-opened: %b %b", a > 32'h8000_0002, b > 32'h8000_0002);
    $display("distinct: %b", a != b);
    $fclose(a);
    $fclose(b);
  end
endmodule
