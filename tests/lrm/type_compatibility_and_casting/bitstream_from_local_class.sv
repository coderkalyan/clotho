// An object with a local member cannot be cast from outside its class.
module top;
  class C;
    local int x;
  endclass
  C o;
  int i;
  initial begin
    o = new;
    i = int'(o);
    $display("done");
  end
endmodule
