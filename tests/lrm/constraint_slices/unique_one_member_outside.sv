// A slice of one element that is written twice the same way is one member of a unique group
// (18.5.4, ruling). A group of one member has no effect, also when the member does not exist
// (18.5.4, ruling), so the slices outside their arrays cause no error here.
module t;
  class C;
    rand bit [3:0] a[4];
    bit [3:0] s[4] = '{1, 2, 3, 4};
    int p;
    constraint random_elements { unique {a[p +: 1], a[p +: 1]}; }
    constraint state_elements { unique {s[p +: 1], s[p +: 1]}; }
  endclass

  C c;

  task automatic show(int p);
    int ret;
    c.p = p;
    ret = c.randomize();
    $display("p %0d returned %0d", p, ret);
  endtask

  initial begin
    c = new;
    show(4);
    show(-1);
    show(1);
  end
endmodule
