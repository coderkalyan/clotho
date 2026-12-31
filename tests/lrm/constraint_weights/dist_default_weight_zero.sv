// default with weight 0 excludes the values that are in no other item (18.5.3).
module t;
  class C;
    rand bit [1:0] x;
    int want;
    constraint c { x dist {1 := 1, default :/ 0}; x == want; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.want = 1;
    ret = c.randomize();
    $display("listed: returned %0d", ret);
    c.want = 2;
    ret = c.randomize();
    $display("in default: returned %0d", ret);
  end
endmodule
