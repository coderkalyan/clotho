// 18.5.7.1: a state value that the loop index selects is read for each element.
module t;
  class C;
    rand bit [1:0] id;
    C others[2];
    constraint k { foreach (others[i]) id != others[i].id; }
  endclass
  C c; int ok, bad;
  initial begin
    c = new;
    foreach (c.others[i]) begin c.others[i] = new; c.others[i].id = 2'(i); end
    repeat (100) begin ok += c.randomize(); bad += int'(c.id == 1); end
    $display("ok=%0d, id equal to others[1].id: %0d", ok, bad);
  end
endmodule
