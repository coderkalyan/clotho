// 11.4.14.4, 6.24.3: the greedy rule holds for <<, with a dynamic array as the item and a string as the source.
module top;
  string source = "ABCDE";
  byte h, t;
  byte m [];
  initial begin
    {<<byte{h, m, t}} = source;
    $display("reversed from a string %h %h", h, t);
    foreach (m[i]) $display("  %h", m[i]);
  end
endmodule
