// 9.4.2: a member of an unpacked structure is singular; only its own change
// counts, however the structure is written.
module top;
  typedef struct {
    int a;
    int b;
  } pair_t;

  pair_t s = '{1, 2};

  always @(s.a) $display("change at %0d", $time);

  initial begin
    #1 s.b = 3;
    #1 s.a = 5;
    #1 s = '{5, 9};  // a keeps its value
    #1 s = '{6, 9};
  end
endmodule
