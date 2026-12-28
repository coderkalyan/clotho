// 18.14.1, 18.14.2: std::randomize() draws the elements from the RNG of the
// calling thread, so seeding the thread again repeats them.
module top;
  int d[], first[];
  process self;

  initial begin
    self = process::self();
    d = new[8];
    self.srandom(9);
    void'(std::randomize(d));
    first = d;
    void'(std::randomize(d));
    $display("next call: new values=%0d", d != first);
    self.srandom(9);
    void'(std::randomize(d));
    $display("seeded again: same=%0d", d == first);
  end
endmodule
