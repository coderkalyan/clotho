// 21.3.4.3: $sscanf reads from an integral expression, and a null character in
// it is white space: before the text, or between two fields.
module top;
  integer code, a, b;
  logic [63:0] v;
  logic [39:0] w;
  logic [7:0] c;
  string s, t;
  initial begin
    v = "12 34";
    code = $sscanf(v, "%d %d", a, b); $display("leading d %0d %0d %0d", code, a, b);
    code = $sscanf(v, " %c", c);      $display("leading c %0d %c", code, c);
    w = {"12", 8'h00, "34"};
    code = $sscanf(w, "%d%d", a, b);  $display("between d %0d %0d %0d", code, a, b);
    code = $sscanf(w, "%s%s", s, t);  $display("between s %0d %s %s", code, s, t);
  end
endmodule
