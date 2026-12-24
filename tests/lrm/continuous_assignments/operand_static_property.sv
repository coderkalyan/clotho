// A static class property is an operand like any variable: the target follows it when a
// method writes it.
module top;
  class C;
    static logic [3:0] val = 4'd1;
    static function void set(input logic [3:0] v);
      val = v;
    endfunction
    function void put(input logic [3:0] v);
      val = v;
    endfunction
  endclass
  C c = new;
  logic [3:0] z;
  assign z = C::val;
  initial begin
    #1 $display("initial value    z=%0d", z);
    C::set(4'd6);
    #1 $display("static method    z=%0d", z);
    c.put(4'd9);
    #1 $display("instance method  z=%0d", z);
  end
endmodule
