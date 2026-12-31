// The argument is a whole packed element. A member of ps[k] is part of that
// random variable when k is 1, and part of a state variable when k is 0.
module part_of_argument;
  typedef struct packed {
    bit [3:0] hi;
    bit [3:0] lo;
  } nibbles_t;

  nibbles_t ps[2];
  int ok;

  initial
    for (int k = 0; k < 2; k++) begin
      ps[0] = 8'h5a;
      ps[1] = 8'hff;
      ok = std::randomize(ps[1]) with {
        ps[1].hi == 4'h3;
        ps[1].lo == ps[k].hi + 4'h1;
      };
      $display("k=%0d ok=%0d ps=%h %h", k, ok, ps[0], ps[1]);
    end
endmodule
