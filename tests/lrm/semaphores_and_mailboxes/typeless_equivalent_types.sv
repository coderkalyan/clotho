// 15.4.6, 6.22.2: the types need only be equivalent, not the same: packed types
// of equal width, state and signedness are.
module top;
  typedef struct packed {
    bit [3:0] hi;
    bit [3:0] lo;
  } pair_t;

  mailbox m = new;
  int i = -5, r;
  bit signed [0:31] vector;
  pair_t pair = 8'ha5;
  bit [7:0] octet;

  initial begin
    m.put(i);
    r = m.try_get(vector);
    $display("int to vector: %0d, %0d", r > 0, vector);
    m.put(pair);
    r = m.try_get(octet);
    $display("structure to vector: %0d, %h", r > 0, octet);
  end
endmodule
