// The with expression may have another type than the element, which is what is returned (7.12.1).
module top;
  string q[$] = '{"25", "100", "9"};
  string r[$];
  initial begin
    r = q.max with (item.atoi);
    $display("max %s", r[0]);
  end
endmodule
