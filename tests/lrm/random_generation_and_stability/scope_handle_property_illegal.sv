// 18.12 (Syntax 18-11): an argument is a variable of the scope. A property reached through a
// class handle is part of an object.
module top;
  class C;
    int x;
  endclass
  C c = new;
  int ok;
  initial begin
    ok = std::randomize(c.x);
    $display("ok=%0d", ok);
  end
endmodule
