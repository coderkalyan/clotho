// An object handle may not be declared randc.
module t;
  class Item;
    rand bit [1:0] x;
  endclass

  class C;
    randc Item it;
  endclass

  C c;

  initial begin
    c = new;
    c.it = new;
    void'(c.randomize());
    $display("done");
  end
endmodule
