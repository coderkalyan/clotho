// A set expression may not be an associative array.
module test;
  typedef int assoc_t[int];
  assoc_t m;
  bit [3:0] a;

  covergroup cg (assoc_t vals);
    cp: coverpoint a {
      bins b[] = vals;
    }
  endgroup

  cg c;

  initial begin
    m[0] = 1;
    c = new(m);
    c.sample();
  end
endmodule
