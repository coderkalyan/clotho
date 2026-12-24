// What a coverpoint expression refers to is worked out at each sample: an array
// index, the last element of a queue, a struct member, the object of a handle. A
// packed struct is covered as a vector of its bits.
module test;
  class holder;
    bit [3:0] v;
  endclass

  typedef struct {bit [3:0] f;} unpacked_t;
  typedef struct packed {bit [1:0] m; bit n;} packed_t;

  bit [3:0] arr[2];
  int i;
  bit [3:0] q[$];
  unpacked_t u;
  holder obj;
  packed_t p;
  int cov, tot;

  covergroup cg;
    pelem: coverpoint arr[i] {
      bins hit = {5};
    }
    plast: coverpoint q[$] {
      bins hit = {5};
    }
    pmember: coverpoint u.f {
      bins hit = {5};
    }
    pobject: coverpoint obj.v {
      bins hit = {5};
    }
    ppacked: coverpoint p;
  endgroup

  cg c;

  initial begin
    arr[1] = 5;
    q.push_back(0);
    obj = new;
    c = new;
    i = 1;
    q.push_back(5);
    u.f = 5;
    obj = new;
    obj.v = 5;
    p = 3'd5;
    c.sample();
    void'(c.pelem.get_inst_coverage(cov, tot));
    $display("array element: %0d of %0d", cov, tot);
    void'(c.plast.get_inst_coverage(cov, tot));
    $display("last of queue: %0d of %0d", cov, tot);
    void'(c.pmember.get_inst_coverage(cov, tot));
    $display("struct member: %0d of %0d", cov, tot);
    void'(c.pobject.get_inst_coverage(cov, tot));
    $display("object property: %0d of %0d", cov, tot);
    void'(c.ppacked.get_inst_coverage(cov, tot));
    $display("packed struct: %0d of %0d", cov, tot);
  end
endmodule
