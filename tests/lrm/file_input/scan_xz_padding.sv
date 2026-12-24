// 21.3.4.3 with 5.7.1: a leading x or z digit fills the rest of a wider variable;
// a leading 0 does not.
module top;
  integer code;
  logic [15:0] h;
  logic [8:0] o;
  logic [3:0] b;
  logic [39:0] d;
  initial begin
    code = $sscanf("x1", "%h", h);  $display("h %h", h);
    code = $sscanf("0x1", "%h", h); $display("h %h", h);
    code = $sscanf("?7", "%o", o);  $display("o %b", o);
    code = $sscanf("X0", "%b", b);  $display("b %b", b);
    code = $sscanf("z", "%d", d);   $display("d %h", d);
  end
endmodule
