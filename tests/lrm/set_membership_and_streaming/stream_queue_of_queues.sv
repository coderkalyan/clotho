// Ruling on 6.24.3, 11.4.14 and 11.4.14.4: a queue of queues gets one element, which takes all the data, or none if
// there is no data.
module top;
  typedef byte qq_t [$][$];
  qq_t by_unpack, by_assign, by_cast;
  byte none [$];
  function automatic void show(string name, qq_t v);
    $write("%s %0d:", name, v.size());
    for (int i = 0; i < v.size(); i++) begin
      $write(" [%0d]", v[i].size());
      for (int j = 0; j < v[i].size(); j++) $write(" %h", v[i][j]);
    end
    $write("\n");
  endfunction
  initial begin
    {>>{by_unpack}} = 24'h010203;
    show("unpack", by_unpack);
    by_assign = {>>{24'h010203}};
    show("assignment", by_assign);
    by_cast = qq_t'(24'h010203);
    show("cast", by_cast);
    by_assign = {>>{none}};
    show("empty", by_assign);
  end
endmodule
