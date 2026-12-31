// An x in state, in an `inside` set beside an element that a random index selects, fails
// the call also under a random guard (18.5.12, Figure 18-3).
module t;
  class C;
    bit [3:0] s[4] = '{1, 2, 3, 4};
    logic [3:0] w = 'x;
    rand bit b;
    rand bit [1:0] y;
    rand bit [3:0] x;
    constraint c { b -> x inside {s[y], w}; }
  endclass
  C c = new;
  int solved;
  initial begin
    repeat (40) if (c.randomize()) solved++;
    $display("solved: %0d", solved);
  end
endmodule
