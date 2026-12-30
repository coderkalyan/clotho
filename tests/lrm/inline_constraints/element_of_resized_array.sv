// A block can name an element that exists only after the class's size constraint has resized
// the array in the same call (18.4, 18.7).
module t;
  class C;
    rand bit [15:0] data[];
    constraint sizes { data.size() == 3; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with { data[2] == 5; };
    $display("returned %0d: size %0d, data[2] %0d", ret, c.data.size(), c.data[2]);
  end
endmodule
