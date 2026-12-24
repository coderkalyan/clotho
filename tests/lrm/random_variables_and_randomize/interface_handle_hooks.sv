// 18.6.2, 8.26.9: the hooks of an object in a rand handle run also when the type
// of the handle is an interface class. The hooks of the implementing class
// override the empty ones of the interface class.
interface class Drawn;
endclass

class Item implements Drawn;
  function void pre_randomize();
    $display("item pre");
  endfunction
  function void post_randomize();
    $display("item post");
  endfunction
endclass

class Holder;
  rand Drawn h;
endclass

module top;
  Holder p = new;
  Item a = new;
  int ok;

  initial begin
    p.h = a;
    ok = p.randomize();
    $display("ok=%0d", ok);
  end
endmodule
