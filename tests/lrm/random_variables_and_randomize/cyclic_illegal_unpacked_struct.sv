// An unpacked structure may not be declared randc.
module t;
  typedef struct {
    rand bit [1:0] x;
  } item_s;

  class C;
    randc item_s s;
  endclass

  C c;

  initial begin
    c = new;
    void'(c.randomize());
    $display("done");
  end
endmodule
