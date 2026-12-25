// 7.10, 7.10.2: elements keep their order and their positions from 0 through a long
// run of pushes at the back and pops at the front, and so do later writes, inserts
// and deletes. Each line counts the elements that differ from the computed value.
module top;
  int q[$];
  string s[$];
  int popped, wrong;

  function automatic string text(int n);
    return $sformatf("element number %0d", n);
  endfunction

  // The value of element k after the insert at 300 and the delete at 500.
  function automatic int edited(int k);
    if (k < 300) return 2 * k;
    if (k == 300) return 5000;
    if (k < 500) return 2 * (k - 1);
    return 2 * k;
  endfunction

  initial begin
    // 1500 pushes and 333 + 500 pops.
    for (int i = 0; i < 1500; i++) begin
      q.push_back(i);
      s.push_back(text(i));
      if (i >= 1000 || i % 3 == 2) begin
        if (q.pop_front() != popped) wrong++;
        if (s.pop_front() != text(popped)) wrong++;
        popped++;
      end
    end
    $display("popped %0d wrong %0d", popped, wrong);

    wrong = 0;
    for (int k = 0; k < q.size(); k++) if (q[k] != k + 833) wrong++;
    $display("int grown %0d wrong %0d", q.size(), wrong);
    wrong = 0;
    for (int k = 0; k < s.size(); k++) if (s[k] != text(k + 833)) wrong++;
    $display("string grown %0d wrong %0d", s.size(), wrong);

    for (int k = 0; k < 667; k++) begin
      q[k] = 2 * k;
      s[k] = text(2 * k);
    end
    q.insert(300, 5000);
    s.insert(300, text(5000));
    q.delete(500);
    s.delete(500);
    wrong = 0;
    for (int k = 0; k < q.size(); k++) if (q[k] != edited(k)) wrong++;
    $display("int edited %0d wrong %0d", q.size(), wrong);
    wrong = 0;
    for (int k = 0; k < s.size(); k++) if (s[k] != text(edited(k))) wrong++;
    $display("string edited %0d wrong %0d", s.size(), wrong);
  end
endmodule
