// 21.3.4.3: a field read with * is skipped; it takes no argument and is not
// counted. A width may follow the *.
module top;
  integer code, a, b;
  logic [7:0] c;
  initial begin
    code = $sscanf("1 2 3", "%d %*d %d", a, b); $display("d %0d %0d %0d", code, a, b);
    code = $sscanf("abc 5", "%*s %d", a);       $display("s %0d %0d", code, a);
    code = $sscanf("xy", "%*c%c", c);           $display("c %0d %c", code, c);
    code = $sscanf("1234", "%*2d%d", a);        $display("width %0d %0d", code, a);
  end
endmodule
