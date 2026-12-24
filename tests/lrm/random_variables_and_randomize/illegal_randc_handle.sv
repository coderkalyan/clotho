class Item;
  rand bit v;
endclass

class C;
  randc Item h;
endclass

module top;
  C p = new;
endmodule
