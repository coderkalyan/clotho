// A slice that reaches outside its array names an element that is not there: an evaluation
// error, whether the indexes are constants or not (18.5.12).
// A group of one member has no effect, also where its member is outside the array (docs/lrm/991.md).
module t;
  class C_rand_slice;
    rand bit [2:0] a[4];
    constraint k { unique { a[3:4] }; }
  endclass
  class C_rand_up;
    rand bit [2:0] a[4];
    constraint k { unique { a[3 +: 2] }; }
  endclass
  class C_rand_down;
    rand bit [2:0] a[4];
    constraint k { unique { a[0 -: 2] }; }
  endclass
  class C_rand_outer;
    rand bit [2:0] m[2][3];
    constraint k { unique { m[1:2] }; }
  endclass
  class C_rand_single;
    rand bit [2:0] a[4];
    constraint k { unique { a[4:4] }; }
  endclass
  class C_state_slice;
    bit [2:0] s[4]; rand bit [2:0] x;
    constraint k { unique { s[3:4], x }; }
  endclass
  class C_state_member;
    typedef struct { bit [2:0] arr[4]; } S; S st[1]; rand bit [2:0] x;
    constraint k { unique { st[0].arr[3:4], x }; }
  endclass
  initial begin
    begin C_rand_slice o = new; $display("rand_slice %0d", o.randomize()); end
    begin C_rand_up o = new; $display("rand_up %0d", o.randomize()); end
    begin C_rand_down o = new; $display("rand_down %0d", o.randomize()); end
    begin C_rand_outer o = new; $display("rand_outer %0d", o.randomize()); end
    begin C_rand_single o = new; $display("rand_single %0d", o.randomize()); end
    begin C_state_slice o = new; $display("state_slice %0d", o.randomize()); end
    begin C_state_member o = new; $display("state_member %0d", o.randomize()); end
  end
endmodule
