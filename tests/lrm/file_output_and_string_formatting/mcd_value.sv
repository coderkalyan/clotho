// $fopen without a type returns a descriptor with one bit set, never bit 0 or bit 31.
module mcd_value;
  logic [31:0] a, b;

  initial begin
    a = $fopen("file_output_and_string_formatting_mcd_value_a.txt");
    b = $fopen("file_output_and_string_formatting_mcd_value_b.txt");
    $display("one bit set: %b %b", $onehot(a), $onehot(b));
    $display("bit 31: %b %b", a[31], b[31]);
    $display("bit 0: %b %b", a[0], b[0]);
    $display("distinct: %b", a != b);
    $fclose(a);
    $fclose(b);
  end
endmodule
