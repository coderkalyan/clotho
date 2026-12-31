// A reduction over a slice has the type of the array's elements (7.12.3), so the sum wraps in
// that width and is extended with its sign: 100 + 50 is -106 as a byte and 150 as bit [7:0],
// and 9 + 9 is 2 as logic [3:0].
module t;
  class C;
    rand int from_byte, from_bit, from_logic;
    byte s[$] = {100, 50, -7, -1};
    bit [7:0] u[$] = {100, 50, 249, 255};
    logic [3:0] l[$] = {9, 9, 1, 2};
    int lo, hi;
    constraint c {
      from_byte == s[lo:hi].sum();
      from_bit == u[lo:hi].sum();
      from_logic == l[lo:hi].sum();
    }
  endclass

  C c;

  task automatic show(int lo, int hi);
    int ret;
    c.lo = lo;
    c.hi = hi;
    ret = c.randomize();
    $display("[%0d:%0d] returned %0d: byte %0d, bit %0d, logic %0d",
             lo, hi, ret, c.from_byte, c.from_bit, c.from_logic);
  endtask

  initial begin
    c = new;
    show(0, 1);
    show(2, 3);
  end
endmodule
