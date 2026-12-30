// The same select of an unpacked array is a slice, whose elements are members (18.5.4).
module t;
  class C;
    rand bit [1:0] v[3:0];
    rand bit [1:0] w;
    constraint u { unique {v[1:0], w}; }
  endclass

  C c;
  bit bad;

  initial begin
    c = new;
    repeat (200)
      if (c.randomize() != 1 || c.v[0] == c.v[1] || c.v[0] == c.w || c.v[1] == c.w) bad = 1;
    $display("wrong: %0d", bad);
  end
endmodule
